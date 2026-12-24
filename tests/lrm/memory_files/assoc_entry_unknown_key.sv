// 21.4, 7.8.6: loading an entry whose key is x writes nothing, creates nothing and is
// reported with a warning.
module test;
  logic [7:0] rows [integer][0:1];
  int nested [integer][integer];
  integer k = 'x;
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_entry_unknown_key.txt", "w");
    $fdisplay(fd, "@0 11 22");
    $fclose(fd);
    fd = $fopen("memory_files_assoc_entry_unknown_key_nested.txt", "w");
    $fdisplay(fd, "@0 1 2 3");
    $fclose(fd);
    rows[0] = '{8'hee, 8'hee};
    nested[0][0] = 7;
    $readmemh("memory_files_assoc_entry_unknown_key.txt", rows[k]);
    $display("array: elements %0d, %h %h", rows.num(), rows[0][0], rows[0][1]);
    $readmemh("memory_files_assoc_entry_unknown_key_nested.txt", nested[k]);
    $display("nested: elements %0d and %0d, %0d", nested.num(), nested[0].num(), nested[0][0]);
  end
endmodule
