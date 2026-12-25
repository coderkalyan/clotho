// 21.4, 7.4.5: loading a row whose index is invalid changes nothing. In a slice
// partly outside the array, the elements that exist are loaded.
module test;
  logic [7:0] mem [0:1][0:1] = '{default: 8'hee};
  logic [7:0] up [0:7] = '{default: 8'hee};
  int outside = 2;
  logic [3:0] unknown = 'x;
  int low = 6;
  int fd;
  initial begin
    fd = $fopen("memory_files_invalid_targets.txt", "w");
    $fdisplay(fd, "11 22 33 44");
    $fclose(fd);
    $readmemh("memory_files_invalid_targets.txt", mem[outside]);
    $display("index outside: %h %h %h %h", mem[0][0], mem[0][1], mem[1][0], mem[1][1]);
    $readmemh("memory_files_invalid_targets.txt", mem[unknown]);
    $display("index x: %h %h %h %h", mem[0][0], mem[0][1], mem[1][0], mem[1][1]);
    $readmemh("memory_files_invalid_targets.txt", up[low +: 4]);
    $display("slice partly outside: %h %h %h %h", up[0], up[5], up[6], up[7]);
  end
endmodule
