// 21.4, 21.4.3: start and finish addresses are indices of the highest
// dimension and set its direction only. Each row still goes from low to high.
module test;
  logic [7:0] mem [0:3][0:1] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_multi_start_above_finish.txt", "w");
    $fdisplay(fd, "20 21 10 11");
    $fclose(fd);
    $readmemh("memory_files_multi_start_above_finish.txt", mem, 2, 1);
    for (int i = 0; i <= 3; i++) $display("mem[%0d]: %h %h", i, mem[i][0], mem[i][1]);
  end
endmodule
