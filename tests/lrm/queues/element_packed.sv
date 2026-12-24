// 7.10, 11.5.2: x and z bits survive in 4-state elements, and part of an element
// can be selected and written after the index, with $ as well.
module top;
  logic [7:0] q[$];
  logic [7:0] v;

  initial begin
    q.push_back(8'b1x0z_01x1);
    q.push_back(8'h00);
    q[$][7:4] = 4'b1010;
    q[1][0] = 1'b1;
    $display("last %b", q[1]);
    $display("part %b", q[0][5:2]);
    v = q.pop_front();
    $display("popped %b", v);
  end
endmodule
