// 21.4: a word past the highest address is dropped, and a later address in the
// file starts a new run.
module test;
  logic [7:0] mem [0:3] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_file_address_after_last.txt", "w");
    $fdisplay(fd, "@2 22 33 44 @0 00 11");
    $fclose(fd);
    $readmemh("memory_files_file_address_after_last.txt", mem);
    for (int i = 0; i <= 3; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
