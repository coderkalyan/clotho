// Two names of one net type match, and in a concatenation each connected
// pair has to match, not all nets of the statement. Every pair is driven
// 1 and 0.
module top;
  wire a, p, r;
  tri b;
  wand c, q, s;
  triand d;
  wor e;
  trior f;
  assign a = 1'b1;
  assign b = 1'b0;
  assign c = 1'b1;
  assign d = 1'b0;
  assign e = 1'b1;
  assign f = 1'b0;
  assign p = 1'b1;
  assign r = 1'b0;
  assign q = 1'b1;
  assign s = 1'b0;
  alias a = b;
  alias c = d;
  alias e = f;
  alias {p, q} = {r, s};

  initial begin
    #1 $display("wire and tri: %b %b", a, b);
    $display("wand and triand: %b %b", c, d);
    $display("wor and trior: %b %b", e, f);
    $display("wire pair beside wand pair: %b%b %b%b", p, q, r, s);
    $finish;
  end
endmodule
