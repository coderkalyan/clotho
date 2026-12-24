// Legal aliases that come close to a repeat or a self alias: one between nets
// that other aliases have already joined, and one between two bits of a vector.
module top;
  wire a, b, c;
  wire [1:0] bus;
  assign c = 1'b1;
  assign bus[0] = 1'b1;
  alias a = b;
  alias b = c;
  alias a = c;
  alias bus[1] = bus[0];

  initial begin
    #1 $display("already joined: %b%b%b", a, b, c);
    $display("two bits of a vector: %b", bus);
    $finish;
  end
endmodule
