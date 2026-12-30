// 11.4.14: one 4-state operand makes the stream 4-state; the fill is still zero bits.
module top;
  bit [7:0] b = 8'hF0;
  logic [7:0] l = 8'bxz01_10zx;
  logic [15:0] r;
  logic [11:0] wide;
  bit [15:0] two_state;
  logic [7:0] q [$];
  initial begin
    r = {>>{b, l}};
    $display("packed %b", r);
    r = {<<4{b, l}};
    $display("re-ordered %b", r);
    wide = {>>{l}};
    $display("filled %b", wide);
    two_state = {>>{b, l}};
    $display("2-state target %b", two_state);
    // A queue of 4-state elements keeps x and z, from a nested stream too.
    q = {>>{l}};
    $display("queue %b", q[0]);
    q = {>>{ {<<4{l}} }};
    $display("queue from nested %b", q[0]);
    q = '{8'h1x, 8'hz4};
    r = {>>{q}};
    $display("from queue %h", r);
  end
endmodule
