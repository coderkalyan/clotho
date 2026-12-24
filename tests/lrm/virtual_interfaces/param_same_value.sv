// Types are the same when the parameters match after conversion to their
// declared type, however the values were given.
interface bus #(parameter int W = 8);
  logic [W-1:0] d;
endinterface

module top;
  bus dflt();
  bus #(8'd8) eight();
  virtual bus v;
  virtual bus #(.W(4 + 4)) w;

  initial begin
    v = eight;
    w = dflt;
    v.d = 8'h12;
    w.d = 8'h34;
    $display("%h %h", eight.d, dflt.d);
    w = v;
    $display("%b", w == eight);
  end
endmodule
