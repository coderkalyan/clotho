// 21.3.4.3: automatic variables of a function as destinations, with the call in
// a loop condition.
module top;
  integer fd;

  function automatic int total(input int file);
    int a, b, sum;
    sum = 0;
    while ($fscanf(file, "%d %d", a, b) == 2) sum = sum + a * b;
    return sum;
  endfunction

  initial begin
    fd = $fopen("file_input_scan_automatic.txt", "w");
    $fwrite(fd, "1 2\n3 4\n");
    $fclose(fd);
    fd = $fopen("file_input_scan_automatic.txt", "r");
    $display("%0d", total(fd));
    $fclose(fd);
  end
endmodule
