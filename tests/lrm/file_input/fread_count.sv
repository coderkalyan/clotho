// 21.3.4.4: count is the largest number of words to load, not of bytes.
module top;
  integer fd, code, i;
  logic [15:0] m [0:5];
  initial begin
    fd = $fopen("file_input_fread_count.txt", "wb");
    $fwrite(fd, "ABCDEFGHIJKL");
    $fclose(fd);
    for (i = 0; i < 6; i = i + 1) m[i] = "..";
    fd = $fopen("file_input_fread_count.txt", "rb");
    code = $fread(m, fd, 2, 3);
    $display("%0d %s%s%s%s%s%s", code, m[0], m[1], m[2], m[3], m[4], m[5]);
    $fclose(fd);
  end
endmodule
