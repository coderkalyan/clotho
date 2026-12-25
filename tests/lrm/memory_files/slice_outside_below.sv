// 21.4, 7.4.5: each position of a slice is judged by itself. The words for positions
// below the array are read and dropped; an x base makes every position invalid.
module test;
  logic [7:0] mem [0:3] = '{default: 8'hee};
  logic [3:0] unknown = 'x;
  int high = 1;
  int fd;
  initial begin
    fd = $fopen("memory_files_slice_outside_below.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    $readmemh("memory_files_slice_outside_below.txt", mem[high -: 3]);
    $display("first position outside: %h %h %h %h", mem[0], mem[1], mem[2], mem[3]);
    mem = '{default: 8'hee};
    $readmemh("memory_files_slice_outside_below.txt", mem[unknown +: 3]);
    $display("unknown base: %h %h %h %h", mem[0], mem[1], mem[2], mem[3]);
  end
endmodule
