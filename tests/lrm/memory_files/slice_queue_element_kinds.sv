// 21.4.1, 21.4.2: in a queue slice too, x and z become 0 in 2-state elements, and a
// 100-bit element keeps every digit.
module test;
  bit [7:0] two_state [$];
  logic [99:0] wide [$];
  int fd;
  initial begin
    fd = $fopen("memory_files_slice_queue_element_kinds.txt", "w");
    $fdisplay(fd, "1x z2");
    $fclose(fd);
    fd = $fopen("memory_files_slice_queue_element_kinds_wide.txt", "w");
    $fdisplay(fd, "x23456789abcdef012345678z");
    $fclose(fd);
    repeat (4) two_state.push_back(8'hee);
    repeat (2) wide.push_back(100'h0);
    $readmemh("memory_files_slice_queue_element_kinds.txt", two_state[1:2]);
    $display("2-state: %h %h %h %h", two_state[0], two_state[1], two_state[2], two_state[3]);
    $readmemh("memory_files_slice_queue_element_kinds_wide.txt", wide[1:$]);
    $display("wide: %0h %h", wide[0], wide[1]);
  end
endmodule
