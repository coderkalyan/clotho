// 21.4, 7.4.3: an array of single bits is a memory too.
module test;
  logic mem [0:3];
  int fd;
  initial begin
    fd = $fopen("memory_files_scalar_elements.txt", "w");
    $fdisplay(fd, "1 0 x z");
    $fclose(fd);
    $readmemb("memory_files_scalar_elements.txt", mem);
    for (int i = 0; i <= 3; i++) $display("mem[%0d]=%b", i, mem[i]);
  end
endmodule
