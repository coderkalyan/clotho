// 21.3.7: without an error, $ferror clears its second argument, also when that is narrower
// than 640 bits, and nothing beside it.
module top;
  integer fd, code;
  logic [15:0] v;
  logic [11:0] w;
  initial begin
    fd = $fopen("file_input_ferror_narrow_destination.txt", "w");
    $fwrite(fd, "AB");
    $fclose(fd);
    fd = $fopen("file_input_ferror_narrow_destination.txt", "r");
    code = $fgetc(fd);
    v = 16'ha5a5;
    code = $ferror(fd, v[7:0]);
    $display("part-select %0d %h", code, v);
    w = 12'habc;
    code = $ferror(fd, w);
    $display("vector %0d %h", code, w);
    $fclose(fd);
  end
endmodule
