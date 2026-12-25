// 21.4, 5.7.1: hexadecimal digits are accepted in either case.
module test;
  logic [23:0] mem [0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_hex_digits.txt", "w");
    $fdisplay(fd, "abcdef ABCDEF");
    $fclose(fd);
    $readmemh("memory_files_hex_digits.txt", mem);
    for (int i = 0; i <= 1; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
