// 4.9.6: a 1-bit net on an input terminal keeps its strength; another expression drives strong.
module top;
  wire p;
  wire [1:0] v;
  wire u [1:0];
  wire struct packed {logic hi; logic lo;} s;
  wire o1, o2, o3, o4, o5;
  pullup p1 (p);
  pullup p2 (v[1]);
  pulldown (weak0) p3 (u[1]);
  pulldown (weak0) p4 (s.hi);
  nmos s1 (o1, p, 1'b1);
  nmos s2 (o2, v[1], 1'b1);
  nmos s3 (o3, u[1], 1'b1);
  nmos s4 (o4, s.hi, 1'b1);
  nmos s5 (o5, ~p, 1'b1);
  initial begin
    #1;
    $display("net        %v", o1);
    $display("select     %v", o2);
    $display("element    %v", o3);
    $display("member     %v", o4);
    $display("expression %v", o5);
  end
endmodule
