// 21.3.4.1, 21.3.4.2, 21.3.4.4: null and 0xFF are characters like any other to
// $fgets, $fread and $ungetc.
module top;
  integer fd, code;
  logic [31:0] v;
  initial begin
    fd = $fopen("file_input_byte_values.txt", "wb");
    $fwrite(fd, "%c%c%c%c", 8'h61, 8'h00, 8'hff, 8'h0a);
    $fclose(fd);
    fd = $fopen("file_input_byte_values.txt", "rb");
    code = $fgets(v, fd);      $display("fgets %0d %h", code, v);
    code = $rewind(fd);
    v = 0;
    code = $fread(v, fd);      $display("fread %0d %h", code, v);
    code = $rewind(fd);
    code = $fgetc(fd);
    code = $ungetc(8'hff, fd); $display("ungetc %0d", code);
    code = $fgetc(fd);         $display("fgetc %0d", code);
    $fclose(fd);
  end
endmodule
