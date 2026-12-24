// 21.4, 5.4: both kinds of comment are skipped, with the numbers, addresses
// and other comment's tokens in them.
module test;
  logic [7:0] mem [0:2];
  int fd;
  initial begin
    fd = $fopen("memory_files_comments.txt", "w");
    $fdisplay(fd, "// 99 @2 98");
    $fdisplay(fd, "/* 97 @1");
    $fdisplay(fd, "96 // */ 11");
    $fdisplay(fd, "22 // 95 /* 94");
    $fdisplay(fd, "33");
    $fclose(fd);
    $readmemh("memory_files_comments.txt", mem);
    for (int i = 0; i <= 2; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
