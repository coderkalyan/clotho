// Each empty argument prints one space, at the start, middle or end of the
// list; a single comma is two empty arguments.
module top;
  initial begin
    $write("a", );
    $write("b",,"c");
    $write(,"d");
    $write(,);
    $display("e");
    $displayh(8'h1f,,8'h2e);
  end
endmodule
