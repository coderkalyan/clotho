// 21.3.4.4: all packed data are read as one integral variable, so a packed array
// is filled from its most significant element, not from its lowest index.
module top;
  integer fd, code;
  logic [2:0][7:0] v;
  initial begin
    fd = $fopen("file_input_fread_packed_array.txt", "wb");
    $fwrite(fd, "ABC");
    $fclose(fd);
    fd = $fopen("file_input_fread_packed_array.txt", "rb");
    code = $fread(v, fd);
    $display("%0d %c %c %c", code, v[2], v[1], v[0]);
    $fclose(fd);
  end
endmodule
