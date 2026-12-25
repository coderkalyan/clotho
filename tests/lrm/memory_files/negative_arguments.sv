// 21.4: start_addr is an address of the array, so it may be negative.
module test;
  logic [7:0] mem [-2:1] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_negative_arguments.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    $readmemh("memory_files_negative_arguments.txt", mem, -1, 0);
    for (int i = -2; i <= 1; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
