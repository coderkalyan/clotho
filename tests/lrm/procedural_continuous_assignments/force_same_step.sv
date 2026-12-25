// 10.6.2, 4.9.1, 4.9.2: a source changes in the statement before a force or a release.
// Whichever update comes first, the force wins while it is active and the current value
// of the source returns after the release.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] e = 4'b0101;
  logic [3:0] v;
  logic [3:0] q;
  wire [3:0] w;
  logic [3:0] f = 4'd1;
  logic [3:0] p = 4'd1;
  wire [3:0] n;

  assign v = a;
  assign w = a;
  assign n = e;

  initial begin
    assign q = a;
    #1 a = 4'd6;
    force v = 4'd9;
    force q = 4'd9;
    force w = 4'd9;
    #1 $display("forced: continuous %0d, assign %0d, net %0d", v, q, w);
    a = 4'd7;
    release v;
    release q;
    release w;
    #1 $display("released: continuous %0d, assign %0d, net %0d", v, q, w);

    // By a ruling on 10.6, the target has its new value in the next statement.
    force f = a;
    $display("next statement: force %0d", f);
    assign p = a;
    $display("next statement: assign %0d", p);
    force n = 4'b1010;
    $display("next statement: net %b", n);
    force n = 4'bzzzz;
    $display("next statement: net forced again %b", n);
  end
endmodule
