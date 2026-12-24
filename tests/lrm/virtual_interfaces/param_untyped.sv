// W has no declared type; here both its value and the type it takes match.
interface bus #(parameter W = 4);
  logic [W-1:0] d;
endinterface

module top;
  bus #(8'd8) b();
  virtual bus #(8'd8) v;

  initial begin
    v = b;
    v.d = 8'h5a;
    $display("%h", b.d);
  end
endmodule
