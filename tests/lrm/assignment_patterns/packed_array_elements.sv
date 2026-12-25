// 10.9.1, 7.4.4: the elements of a packed array can have several bits. Items go from the left
// bound to the right bound and keys name declared indices, whichever way the range runs.
module top;
  logic [3:0][7:0] down;
  logic [0:3][7:0] up;
  logic [1:0][7:0] r;
  logic [0:1][3:0] m [2];
  initial begin
    down = '{8'h11, 8'h22, 8'h33, 8'h44};
    up = '{8'h11, 8'h22, 8'h33, 8'h44};
    $display("positional: %h %h", down, up);
    down = '{0:8'h11, 1:8'h22, 2:8'h33, 3:8'h44};
    up = '{0:8'h11, 1:8'h22, 2:8'h33, 3:8'h44};
    $display("keyed: %h %h", down, up);
    r = '{2{7}};
    $display("replicated: %h", r);
    m = '{'{1, 2}, '{1:4, 0:3}};
    $display("nested: %h %h", m[0], m[1]);
  end
endmodule
