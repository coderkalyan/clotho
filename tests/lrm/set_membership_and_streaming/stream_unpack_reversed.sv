// 11.4.14.3: << in a target re-orders the whole stream, not each target by itself.
module top;
  logic [15:0] a;
  logic [7:0] b;
  logic [5:0] c, again;
  initial begin
    {<<byte{a, b}} = 24'h123456;
    $display("whole blocks %h %h", a, b);
    // Ruling on 11.4.14.3 with 11.4.14.2: an unpack undoes a pack exactly, also with a short block.
    {<<4{c}} = 6'b010111;
    $display("short block %b", c);
    again = {<<4{c}};
    $display("packed again %b", again);
  end
endmodule
