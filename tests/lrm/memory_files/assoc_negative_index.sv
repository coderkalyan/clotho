// 21.4, 21.4.1, 7.8.4: an associative index may be negative: as an argument,
// and in the file as two's complement in the width of the index type.
module test;
  logic [7:0] by_int [int];
  logic [7:0] by_byte [byte];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_negative_index.txt", "w");
    $fdisplay(fd, "11 22 33 44");
    $fclose(fd);
    $readmemh("memory_files_assoc_negative_index.txt", by_int, -2, 1);
    $display("arguments: elements %0d", by_int.num());
    foreach (by_int[i]) $display("by_int[%0d]=%h", i, by_int[i]);
    fd = $fopen("memory_files_assoc_negative_index_at.txt", "w");
    $fdisplay(fd, "@ff 55");
    $fclose(fd);
    $readmemh("memory_files_assoc_negative_index_at.txt", by_byte);
    $display("file address: elements %0d", by_byte.num());
    foreach (by_byte[i]) $display("by_byte[%0d]=%h", i, by_byte[i]);
  end
endmodule
