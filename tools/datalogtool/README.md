# DataLog Tool

Run DataLog Tool with one or more datalog filenames to open them on startup:

```text
datalogtool "C:\Robot Logs\first.wpilog" "C:\Robot Logs\second.wpilog"
```

On Windows, you can also drag files onto the application icon or a shortcut to
open them. Running without filenames opens the tool normally.

Use `--save-dir <directory>` to select the directory for the tool's settings:

```text
datalogtool --save-dir "C:\DataLog Settings" "C:\Robot Logs\first.wpilog"
```

The settings directory was previously a positional argument; it now requires
`--save-dir`. Use `--` to stop option parsing if a filename matches an option.

## Structured values in CSV exports

By default, both List and Table exports write each struct or protobuf sample
as JSON in one CSV cell. Struct arrays and repeated protobuf fields become
JSON arrays.

In **Table** mode, check **Expand struct and protobuf fields** to give each
field its own column. Open an entry in **Entries** to select individual
fields or array elements. Checking a parent selects all its descendants.
A partially filled entry checkbox means you selected individual fields,
even if you checked every field. Check the entry itself to select the
whole entry. Closing a log or switching modes preserves that distinction.
If you close a log with individual fields selected, the tool may scan the
remaining logs before enabling export, even in List mode. This checks
which selected fields are still present.

The tool scans each open log for fields, including those that only appear in
later samples. Field selection becomes available when all scans finish.
The tree shows fields from all open logs. Each CSV includes only the
selected fields found in that log. Nested field names use dots and array
indices start at zero, as in `pose.translation.x` and
`Scheduler.running_commands[0].name`. Missing values leave blank cells.
When timestamp fuzziness groups several samples of an entry, the last sample
supplies all its fields.

If an entry changes between structured and plain values in a log, selecting
the whole entry keeps both types in one column. Selecting fields individually
exports those fields and skips plain samples in every log.

DataLog Tool uses the schemas embedded in each log, even when you deselect
the `.schema` entries. If you export the schemas themselves, struct schemas
appear as text and binary protobuf descriptors as Base64. Values that cannot
be decoded, including those with missing schemas, appear as `<invalid>`.
