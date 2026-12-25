// 21.4: a 5-bit word takes two hexadecimal digits.
module test;
  logic [4:0] mem [0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_partial_top_digit.txt", "w");
    $fdisplay(fd, "1f 0a");
    $fclose(fd);
    $readmemh("memory_files_partial_top_digit.txt", mem);
    for (int i = 0; i <= 1; i++) $display("mem[%0d]=%b", i, mem[i]);
  end
endmodule
