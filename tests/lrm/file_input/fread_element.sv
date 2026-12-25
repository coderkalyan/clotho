// 21.3.4.4: one element of a memory is packed data, so $fread loads it alone.
module top;
  integer fd, code;
  logic [7:0] m [0:3];
  initial begin
    fd = $fopen("file_input_fread_element.txt", "wb");
    $fwrite(fd, "AB");
    $fclose(fd);
    m = '{default: 8'h2e};
    fd = $fopen("file_input_fread_element.txt", "rb");
    code = $fread(m[1], fd);
    $display("%0d %c%c%c%c", code, m[0], m[1], m[2], m[3]);
    code = $fgetc(fd);
    $display("next %c", code);
    $fclose(fd);
  end
endmodule
