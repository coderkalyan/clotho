// 25.10: a hierarchical name reaches an object that the modport of the port
// does not list.
interface bus;
  logic [7:0] listed = 8'h11, hidden;
  modport mp (input listed);
endinterface

module show (bus.mp p);
  initial begin
    #1 top.b.hidden = 8'h44;
    #1 $display("%h %h", p.listed, top.b.hidden);
  end
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
