// 9.4.2.2: a statement that reads m[i] waits for the index and for m. By ruling
// that is the whole array, not only the element read.
module top;
  int m [4] = '{10, 20, 30, 40};
  int i = 0, y = 0;

  always @* begin
    y = m[i];
    $display("ran at %0d", $time);
  end

  initial begin
    #1 i = 2;
    #1 m[2] = 31;  // the element read
    #1 m[1] = 7;   // another element
  end
endmodule
