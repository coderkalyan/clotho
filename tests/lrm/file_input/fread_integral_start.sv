// 21.3.4.4: start and count are ignored when $fread loads an integral variable.
module top;
  integer fd, code;
  logic [31:0] v;
  initial begin
    fd = $fopen("file_input_fread_integral_start.txt", "wb");
    $fwrite(fd, "ABCDEF");
    $fclose(fd);
    fd = $fopen("file_input_fread_integral_start.txt", "rb");
    code = $fread(v, fd, 2, 1);
    $display("%0d %h", code, v);
    $fclose(fd);
  end
endmodule
