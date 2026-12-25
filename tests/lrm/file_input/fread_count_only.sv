// 21.3.4.4: count can be given without start; loading then begins at the lowest
// address.
module top;
  integer fd, code, i;
  logic [7:0] m [2:5];
  initial begin
    fd = $fopen("file_input_fread_count_only.txt", "wb");
    $fwrite(fd, "ABCD");
    $fclose(fd);
    for (i = 2; i <= 5; i = i + 1) m[i] = ".";
    fd = $fopen("file_input_fread_count_only.txt", "rb");
    code = $fread(m, fd, , 1);
    $display("%0d %c%c%c%c", code, m[2], m[3], m[4], m[5]);
    $fclose(fd);
  end
endmodule
