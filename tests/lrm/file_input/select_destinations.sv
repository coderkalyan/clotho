// 21.3.4.2, 21.3.4.4: a part-select is a destination of its own width for $fgets and $fread;
// the other bits of the vector keep theirs.
module top;
  integer fd, code;
  logic [15:0] v;
  initial begin
    fd = $fopen("file_input_select_destinations.txt", "wb");
    $fwrite(fd, "AB");
    $fclose(fd);
    fd = $fopen("file_input_select_destinations.txt", "rb");
    v = 16'ha5a5;
    code = $fgets(v[7:0], fd);
    $display("fgets %0d %h", code, v);
    v = 16'ha5a5;
    code = $fread(v[11:4], fd);
    $display("fread %0d %h", code, v);
    $fclose(fd);
  end
endmodule
