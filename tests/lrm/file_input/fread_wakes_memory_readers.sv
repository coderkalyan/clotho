// 9.4.2, 10.3.2, 21.3.4.4: elements that $fread loads wake an event control and a
// continuous assignment that read them.
module top;
  integer fd, code;
  bit [7:0] m [0:3];
  wire [7:0] y = m[1];

  always @(m[2]) $display("event control %h at %0d", m[2], $time);

  initial begin
    fd = $fopen("file_input_fread_wakes_memory_readers.txt", "wb");
    $fwrite(fd, "ABCD");
    $fclose(fd);
    fd = $fopen("file_input_fread_wakes_memory_readers.txt", "rb");
    #1 code = $fread(m, fd);
    $fclose(fd);
    #1 $display("continuous assignment %h", y);
  end
endmodule
