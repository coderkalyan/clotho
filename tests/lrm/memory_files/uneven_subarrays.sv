// 21.4.1, 21.4.3: each dynamic subarray takes as many words as it has elements
// at the time.
module test;
  logic [7:0] mem [0:1][];
  int fd;
  initial begin
    fd = $fopen("memory_files_uneven_subarrays.txt", "w");
    $fdisplay(fd, "01 11 12 13");
    $fclose(fd);
    mem[0] = new[1];
    mem[1] = new[3];
    $readmemh("memory_files_uneven_subarrays.txt", mem);
    $display("mem[0]: size %0d, %h", mem[0].size(), mem[0][0]);
    $display("mem[1]: size %0d, %h %h %h", mem[1].size(), mem[1][0], mem[1][1], mem[1][2]);
  end
endmodule
