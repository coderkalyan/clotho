// 21.4: $readmemb reads binary numbers, one bit for each digit, x and z
// included.
module test;
  logic [7:0] mem [0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_binary_numbers.txt", "w");
    $fdisplay(fd, "10110001 01xz_XZ10");
    $fclose(fd);
    $readmemb("memory_files_binary_numbers.txt", mem);
    for (int i = 0; i <= 1; i++) $display("mem[%0d]=%b", i, mem[i]);
  end
endmodule
