// 21.4, 7.4.5: a slice of constant size may have a variable position, given by
// its low end or its high end. Addresses are still indices of the array.
module test;
  logic [7:0] down [5:0] = '{default: 8'hee};
  logic [7:0] up [0:7] = '{default: 8'hee};
  int high = 4;
  int low = 2;
  int fd;
  initial begin
    fd = $fopen("memory_files_slice_variable_position.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    $readmemh("memory_files_slice_variable_position.txt", down[high -: 3]);
    for (int i = 0; i <= 5; i++) $display("down[%0d]=%h", i, down[i]);
    fd = $fopen("memory_files_slice_variable_position_up.txt", "w");
    $fdisplay(fd, "44 55");
    $fclose(fd);
    $readmemh("memory_files_slice_variable_position_up.txt", up[low +: 4], 4);
    for (int i = 0; i <= 7; i++) $display("up[%0d]=%h", i, up[i]);
  end
endmodule
