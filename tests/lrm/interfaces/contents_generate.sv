// 25.3, 25.8, 23.6: an interface's generate blocks follow its parameters and have names.
interface reverse #(parameter int W = 4, parameter bit INV = 0);
  logic [W-1:0] d;
  wire [W-1:0] q;
  for (genvar g = 0; g < W; g++) begin : b
    wire s;
    assign s = d[W-1-g];
    if (INV) begin : n
      assign q[g] = ~s;
    end
    else begin : t
      assign q[g] = s;
    end
  end
endinterface

module top;
  reverse #(4, 0) i();
  reverse #(6, 1) j();
  initial begin
    i.d = 4'b0011;
    j.d = 6'b000110;
    #1 $display("values: %b %b", i.q, j.q);
    $display("in blocks: %b %b", i.b[0].s, i.b[3].s);
  end
endmodule
