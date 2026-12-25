// 21.4: the last number counts even when nothing follows it in the file.
module test;
  logic [7:0] mem [0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_no_final_newline.txt", "w");
    $fwrite(fd, "11\n22");
    $fclose(fd);
    $readmemh("memory_files_no_final_newline.txt", mem);
    for (int i = 0; i <= 1; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
