// The grammar lets an interface contain an alias statement.
interface link;
  logic d;
  wire a, b;
  assign a = d;
  alias a = b;
endinterface

module top;
  link l();

  initial begin
    l.d = 1'b1;
    #1 $display("b=%b", l.b);
    $finish;
  end
endmodule
