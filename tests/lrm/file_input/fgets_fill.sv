// 21.3.4.2: $fgets stops when an integral variable is filled and leaves the rest
// of the line for the next read. Shorter text is right justified and filled with
// zeros (5.9).
module top;
  integer fd, code;
  logic [23:0] v;
  initial begin
    fd = $fopen("file_input_fgets_fill.txt", "w");
    $fwrite(fd, "abcdef\n");
    $fclose(fd);
    fd = $fopen("file_input_fgets_fill.txt", "r");
    code = $fgets(v, fd); $display("full %0d %h", code, v);
    code = $fgets(v, fd); $display("full %0d %h", code, v);
    code = $fgets(v, fd); $display("short %0d %h", code, v);
    $fclose(fd);
  end
endmodule
