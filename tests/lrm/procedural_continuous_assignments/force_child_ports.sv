// 4.9.6, 10.6.2: ports are continuous assignments. A forced output variable of a child
// reaches the parent. A forced input net of a child does not reach the variable
// connected to it.
module child (input logic [7:0] p, output logic [7:0] o);
  assign o = p + 8'd1;
endmodule

module top;
  logic [7:0] x = 8'd5;
  logic [7:0] y;

  child u (.p(x), .o(y));

  task show(input string label);
    $display("%s: x=%0d p=%0d y=%0d", label, x, u.p, y);
  endtask

  initial begin
    #1 show("driven");
    force u.o = 8'd40;
    #1 show("output forced");
    release u.o;
    #1 show("output released");
    force u.p = 8'd9;
    #1 show("input forced");
    x = 8'd7;
    #1 show("x changed");
    release u.p;
    #1 show("input released");
  end
endmodule
