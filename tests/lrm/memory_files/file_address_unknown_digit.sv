// 21.4: an address in the file is a hexadecimal number, so an x digit in it is
// an error, and nothing is loaded there.
module test;
  logic [7:0] mem [0:3] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_file_address_unknown_digit.txt", "w");
    $fdisplay(fd, "11 @x 22 33");
    $fclose(fd);
    $readmemh("memory_files_file_address_unknown_digit.txt", mem);
    for (int i = 0; i <= 3; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
