// 21.4, 21.4.1, 7.8.7: loading a slice of an entry that does not exist creates the
// entry, and so does loading an entry that is itself an associative array.
module test;
  logic [7:0] rows [integer][0:2];
  int nested [integer][integer];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_entry_parts.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    fd = $fopen("memory_files_assoc_entry_parts_nested.txt", "w");
    $fdisplay(fd, "@0 1 2 3");
    $fclose(fd);
    $readmemh("memory_files_assoc_entry_parts.txt", rows[9][1:2]);
    $display("slice: elements %0d, %h %h %h", rows.num(), rows[9][0], rows[9][1], rows[9][2]);
    $readmemh("memory_files_assoc_entry_parts_nested.txt", nested[3]);
    $display("nested: elements %0d and %0d, %0d %0d %0d", nested.num(), nested[3].num(),
             nested[3][0], nested[3][1], nested[3][2]);
  end
endmodule
