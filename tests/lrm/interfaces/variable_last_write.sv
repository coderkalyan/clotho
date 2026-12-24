// 25.3.2, 6.5: several modules may write one interface variable; the last write holds.
interface bus;
  logic [7:0] v;
endinterface

module writer #(parameter int T = 1, parameter logic [7:0] V = 0)(bus p);
  initial #T p.v = V;
endmodule

module top;
  bus i();
  writer #(10, 8'h11) a(.p(i));
  writer #(20, 8'h22) b(.p(i));
  initial begin
    #15 $display("after first write %h", i.v);
    #10 $display("after second write %h", i.v);
  end
endmodule
