// 21.4: with a start address alone, loading goes up to the highest address,
// whichever way the array is declared.
module test;
  logic [7:0] mem [7:0] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_start_only.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    $readmemh("memory_files_start_only.txt", mem, 5);
    for (int i = 0; i <= 7; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
