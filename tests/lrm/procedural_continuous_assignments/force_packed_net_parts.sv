// 10.6.2, 7.2.1, 7.4.1: by a ruling on 10.6.2, a packed array element and a packed
// structure member are parts of a vector, so they can be forced on a net.
module top;
  typedef struct packed {
    logic [3:0] f;
    logic [3:0] g;
  } pair_t;

  logic [7:0] d = 8'h12;
  wire [1:0][3:0] n;
  wire pair_t s;

  assign n = d;
  assign s = d;

  initial begin
    #1 force n[1] = 4'h9;
    force s.g = 4'h9;
    #1 d = 8'h34;
    #1 $display("element forced: %h", n);
    $display("member forced: %h", s);
    release n[1];
    release s.g;
    #1 $display("released: %h %h", n, s);
  end
endmodule
