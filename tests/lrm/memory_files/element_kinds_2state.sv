// 21.4.1, 21.4.2: x and z become 0 in 2-state elements of every kind of array.
module test;
  bit [7:0] grid [0:0][0:1];
  bit [7:0] part [0:3];
  bit [7:0] q [$];
  bit [7:0] a [int];
  int fd;
  initial begin
    fd = $fopen("memory_files_element_kinds_2state.txt", "w");
    $fdisplay(fd, "1x z2");
    $fclose(fd);
    $readmemh("memory_files_element_kinds_2state.txt", grid);
    $display("two dimensions: %h %h", grid[0][0], grid[0][1]);
    $readmemh("memory_files_element_kinds_2state.txt", part[1:2]);
    $display("slice: %h %h", part[1], part[2]);
    repeat (2) q.push_back(8'hee);
    $readmemh("memory_files_element_kinds_2state.txt", q);
    $display("queue: %h %h", q[0], q[1]);
    $readmemh("memory_files_element_kinds_2state.txt", a, 5, 6);
    $display("associative: %h %h", a[5], a[6]);
  end
endmodule
