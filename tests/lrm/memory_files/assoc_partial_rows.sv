// 21.4.1, 21.4.3, 7.8.7: elements of an associative array that are descending or have two
// dimensions are filled from low to high. A new element that the numbers do not fill
// has x in the rest.
module test;
  logic [7:0] a [int][2:0];
  logic [7:0] b [int][1:0][0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_partial_rows.txt", "w");
    $fdisplay(fd, "@0 01 02 03 04 05 06 @5 07 08");
    $fclose(fd);
    $readmemh("memory_files_assoc_partial_rows.txt", a);
    $display("descending: %0d elements", a.num());
    foreach (a[k]) $display("%0d: %h %h %h", k, a[k][0], a[k][1], a[k][2]);
    $readmemh("memory_files_assoc_partial_rows.txt", b);
    $display("two dimensions: %0d elements", b.num());
    foreach (b[k])
      $display("%0d: %h %h %h %h", k, b[k][0][0], b[k][0][1], b[k][1][0], b[k][1][1]);
  end
endmodule
