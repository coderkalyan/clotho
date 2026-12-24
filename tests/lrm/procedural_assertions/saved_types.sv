// 16.14.6.1, 6.24.1: automatic variables and const casts of any type are saved, for the property and
// for the action block. Each action copies its saved value; a line without the value shows a failure.
module t;
  typedef struct { int n; } pair_t;
  bit clk, go;

  string as_out, cs_out, cs = "c";
  real ar_out, cr_out, cr = 2.5;
  bit [199:0] aw_out, cw_out, cw = 200'b1 << 198;
  pair_t ap_out, cp_out, cp = '{2}, two = '{2};

  always @(go) begin
    automatic string s = "a";
    automatic real r = 1.5;
    automatic bit [199:0] w = 200'b1 << 199;
    automatic pair_t p = '{1};
    assert property (@(posedge clk) s == "a") as_out = s; else ;
    assert property (@(posedge clk) r == 1.5) ar_out = r; else ;
    assert property (@(posedge clk) w == (200'b1 << 199)) aw_out = w; else ;
    assert property (@(posedge clk) p.n == 1) ap_out = p; else ;
    s = "x";
    r = 0;
    w = 0;
    p.n = 0;
  end

  always @(go) begin
    assert property (@(posedge clk) const'(cs) == "c") cs_out = const'(cs); else ;
    assert property (@(posedge clk) const'(cr) == 2.5) cr_out = const'(cr); else ;
    assert property (@(posedge clk) const'(cw) == (200'b1 << 198)) cw_out = const'(cw); else ;
    assert property (@(posedge clk) const'(cp) == two) cp_out = const'(cp); else ;
    cs = "x";
    cr = 0;
    cw = 0;
    cp.n = 0;
  end

  initial begin
    #5 go = 1;
    #5 clk = 1;
    #10 $display("automatic string %s", as_out);
    $display("automatic real %0.1f", ar_out);
    $display("automatic wide %b", aw_out[199:198]);
    $display("automatic struct %0d", ap_out.n);
    $display("const string %s", cs_out);
    $display("const real %0.1f", cr_out);
    $display("const wide %b", cw_out[199:198]);
    $display("const struct %0d", cp_out.n);
    $finish;
  end
endmodule
