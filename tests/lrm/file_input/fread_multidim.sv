// 21.3.4.4 with 21.4.3: a multidimensional array is loaded row by row, each
// dimension from its lowest address, and start selects a row.
module top;
  integer fd, code;
  logic [7:0] m [0:1][2:0];
  initial begin
    fd = $fopen("file_input_fread_multidim.txt", "wb");
    $fwrite(fd, "ABCDEFGH");
    $fclose(fd);
    fd = $fopen("file_input_fread_multidim.txt", "rb");
    code = $fread(m, fd);
    $display("all %0d %c%c%c %c%c%c", code,
             m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2]);
    code = $rewind(fd);
    code = $fread(m, fd, 1);
    $display("start %0d %c%c%c %c%c%c", code,
             m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2]);
    $fclose(fd);
  end
endmodule
