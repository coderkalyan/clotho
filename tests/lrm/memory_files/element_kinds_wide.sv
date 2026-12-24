// 21.4.1: 100-bit elements keep every digit, x and z included, in every kind
// of array.
module test;
  logic [99:0] grid [0:0][0:1];
  logic [99:0] part [0:3];
  logic [99:0] q [$];
  logic [99:0] a [int];
  int fd;
  initial begin
    fd = $fopen("memory_files_element_kinds_wide.txt", "w");
    $fdisplay(fd, "x23456789abcdef012345678z");
    $fdisplay(fd, "1000000000000000000000000");
    $fclose(fd);
    $readmemh("memory_files_element_kinds_wide.txt", grid);
    $display("two dimensions: %h %h", grid[0][0], grid[0][1]);
    $readmemh("memory_files_element_kinds_wide.txt", part[1:2]);
    $display("slice: %h %h", part[1], part[2]);
    repeat (2) q.push_back(100'h0);
    $readmemh("memory_files_element_kinds_wide.txt", q);
    $display("queue: %h %h", q[0], q[1]);
    $readmemh("memory_files_element_kinds_wide.txt", a, 5, 6);
    $display("associative: %h %h", a[5], a[6]);
  end
endmodule
