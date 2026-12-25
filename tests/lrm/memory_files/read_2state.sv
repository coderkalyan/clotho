// 21.4.2: for a 2-state element the x and z bits of a number become 0, and
// its other bits are kept.
module test;
  int mem [0:2];
  bit [99:0] wide [0:0];
  int fd;
  initial begin
    fd = $fopen("memory_files_read_2state.txt", "w");
    $fdisplay(fd, "1x2z3 x5 fffffffe");
    $fclose(fd);
    $readmemh("memory_files_read_2state.txt", mem);
    $display("x and z inside: %h", mem[0]);
    $display("leftmost x: %h", mem[1]);
    $display("negative: %0d", mem[2]);
    fd = $fopen("memory_files_read_2state_wide.txt", "w");
    $fdisplay(fd, "z00000000xxxxxxxx1234567z");
    $fclose(fd);
    $readmemh("memory_files_read_2state_wide.txt", wide);
    $display("wide: %h", wide[0]);
  end
endmodule
