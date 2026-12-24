// 21.4, 21.4.3: start and finish addresses apply to the highest dimension of
// the subarray that memory_name selects, here [4:7].
module test;
  logic [7:0] mem [0:1][4:7][0:1] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_subarray_addresses.txt", "w");
    $fdisplay(fd, "60 61 50 51");
    $fclose(fd);
    $readmemh("memory_files_subarray_addresses.txt", mem[1], 6, 5);
    for (int i = 0; i <= 1; i++)
      for (int j = 4; j <= 7; j++)
        $display("mem[%0d][%0d]: %h %h", i, j, mem[i][j][0], mem[i][j][1]);
  end
endmodule
