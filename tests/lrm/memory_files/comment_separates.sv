// 21.4: a comment alone, without white space, separates two numbers.
module test;
  logic [7:0] mem [0:2];
  int fd;
  initial begin
    fd = $fopen("memory_files_comment_separates.txt", "w");
    $fdisplay(fd, "11/*c*/22//c");
    $fdisplay(fd, "33");
    $fclose(fd);
    $readmemh("memory_files_comment_separates.txt", mem);
    for (int i = 0; i <= 2; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
