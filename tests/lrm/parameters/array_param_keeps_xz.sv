// 6.20.2, 6.3.1: x and z survive in the elements of an unpacked array parameter, and in a
// structure member of one, when read through a variable index.
module top;
  typedef struct {
    int n;
    logic [3:0] f;
  } rec_t;
  localparam logic [3:0] V [0:3] = '{4'b10x1, 4'bzzzz, 4'h5, 4'bx0z1};
  localparam rec_t R [0:1] = '{'{1, 4'bx01z}, '{3, 4'hF}};
  logic [3:0] v;
  initial begin
    for (int i = 0; i < 4; i++) begin
      v = V[i];
      $display("element %0d: %b", i, v);
    end
    for (int i = 0; i < 2; i++) begin
      v = R[i].f;
      $display("member %0d: %b", i, v);
    end
  end
endmodule
