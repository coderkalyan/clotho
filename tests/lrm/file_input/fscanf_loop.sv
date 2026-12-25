// 21.3.4.3: repeated calls go on through the file, across lines, and return -1
// when only white space is left.
module top;
  integer fd, code, n;
  integer m [0:7];
  initial begin
    fd = $fopen("file_input_fscanf_loop.txt", "w");
    $fwrite(fd, "10 20\n30\n");
    $fclose(fd);
    fd = $fopen("file_input_fscanf_loop.txt", "r");
    n = 0;
    code = $fscanf(fd, "%d", m[n]);
    while (code == 1 && n < 7) begin
      n = n + 1;
      code = $fscanf(fd, "%d", m[n]);
    end
    $display("%0d values, then %0d", n, code);
    $display("%0d %0d %0d", m[0], m[1], m[2]);
    $fclose(fd);
  end
endmodule
