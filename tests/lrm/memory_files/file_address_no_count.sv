// 21.4: the word count is checked only when the file has no addresses, so a
// sparse file gives no warning. Addresses without words keep their values.
module test;
  logic [7:0] mem [0:7] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_file_address_no_count.txt", "w");
    $fdisplay(fd, "@2 22 @5 55");
    $fclose(fd);
    $readmemh("memory_files_file_address_no_count.txt", mem, 0, 7);
    for (int i = 0; i <= 7; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
