// 21.4.1, 7.4.5: loading an associative array that is an element outside a fixed-size
// array creates no element anywhere.
module test;
  logic [7:0] arrays [0:1][int];
  int outside = 7;
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_invalid_element.txt", "w");
    $fdisplay(fd, "@1 aa @4 cc");
    $fclose(fd);
    arrays[1][9] = 8'hee;
    $readmemh("memory_files_assoc_invalid_element.txt", arrays[outside]);
    $display("elements %0d %0d, %h", arrays[0].num(), arrays[1].num(), arrays[1][9]);
  end
endmodule
