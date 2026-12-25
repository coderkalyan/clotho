// 21.3.4.4: a count past the end of the memory is cut off there. A start outside
// the memory, or unknown, reads nothing and returns 0.
module top;
  integer fd, code, start;
  logic [7:0] m [0:3];
  initial begin
    fd = $fopen("file_input_fread_range.txt", "wb");
    $fwrite(fd, "ABCDE");
    $fclose(fd);
    m = '{default: 8'h2e};
    fd = $fopen("file_input_fread_range.txt", "rb");
    start = 2;
    code = $fread(m, fd, start, 9);
    $display("count %0d %c%c%c%c", code, m[0], m[1], m[2], m[3]);
    start = 4;
    code = $fread(m, fd, start);
    $display("outside %0d %c%c%c%c", code, m[0], m[1], m[2], m[3]);
    start = 'x;
    code = $fread(m, fd, start);
    $display("unknown %0d %c%c%c%c", code, m[0], m[1], m[2], m[3]);
    code = $fgetc(fd);
    $display("next %c", code);
    $fclose(fd);
  end
endmodule
