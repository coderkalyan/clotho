module test;
  logic [1:0] p;
  bit [1:0] b = 2'b10;
  bit yes = 1'b1;
  int r;

  initial begin
    p = 2'b1x;
    if (p matches 2'b1x) $display("if x: match");
    else $display("if x: no match");
    case (p) matches
      2'b1z   : $display("case x: matched z");
      2'b1x   : $display("case x: matched x");
      default : $display("case x: default");
    endcase
    p = 2'b1z;
    r = p matches 2'b1z &&& yes ? 1 : 2;
    $display("conditional z: %0d", r);
    if (b matches 2'b1x) $display("2-state value: match");
    else $display("2-state value: no match");
  end
endmodule
