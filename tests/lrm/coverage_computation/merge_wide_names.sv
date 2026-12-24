// 19.11.3: bin names hold whole values, so bins of a 100-bit coverpoint whose values or
// ranges differ only above bit 63 do not overlap.
module t;
  localparam bit [99:0] P = (100'd1 << 80) | 100'd5;
  localparam bit [99:0] Q = (100'd1 << 81) | 100'd5;
  bit [99:0] w, z;
  int c, n;
  real r;
  covergroup ck (bit [99:0] k);
    type_option.merge_instances = 1;
    cp: coverpoint w { bins b[] = {k}; }
  endgroup
  covergroup ca (int m);
    type_option.merge_instances = 1;
    option.auto_bin_max = m;
    cp: coverpoint z;
  endgroup
  ck g1 = new(P);
  ck g2 = new(Q);
  ck g3 = new(P);
  ca a1 = new(4);
  ca a2 = new(2);
  initial begin
    w = P;
    g1.sample();
    $display("values %0.2f", ck::get_coverage());
    a1.sample();
    r = ca::cp::get_coverage(c, n);
    $display("ranges %0d of %0d", c, n);
    a2.sample();
    r = ca::cp::get_coverage(c, n);
    $display("ranges %0d of %0d", c, n);
  end
endmodule
