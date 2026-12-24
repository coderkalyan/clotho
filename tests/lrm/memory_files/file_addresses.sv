// 21.4: each address in the file moves loading to that address, forward or
// back, and the words after it go to successive addresses.
module test;
  logic [7:0] mem [0:5];
  int fd;
  initial begin
    fd = $fopen("memory_files_file_addresses.txt", "w");
    $fdisplay(fd, "@2 22 33");
    $fdisplay(fd, "@0");
    $fdisplay(fd, "00 11");
    $fdisplay(fd, "@4 44 55");
    $fclose(fd);
    $readmemh("memory_files_file_addresses.txt", mem);
    for (int i = 0; i <= 5; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
