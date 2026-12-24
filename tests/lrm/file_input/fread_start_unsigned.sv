// 21.3.4.4: a start of 200 in an unsigned 8-bit variable is address 200. A count of 0
// allows no location, so nothing is loaded or read.
module top;
  integer fd, code;
  logic [7:0] m [0:255];
  logic [7:0] start;
  initial begin
    fd = $fopen("file_input_fread_start_unsigned.txt", "wb");
    $fwrite(fd, "ABC");
    $fclose(fd);
    m = '{default: 8'h2e};
    start = 200;
    fd = $fopen("file_input_fread_start_unsigned.txt", "rb");
    code = $fread(m, fd, start, 0);
    $display("count 0: %0d %c%c", code, m[200], m[201]);
    code = $fread(m, fd, start, 2);
    $display("count 2: %0d %c%c%c%c", code, m[199], m[200], m[201], m[202]);
    $fclose(fd);
  end
endmodule
