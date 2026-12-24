// 11.4.4 to 11.4.9, 11.4.11: in operands wider than a machine word, x bits and the
// known bits that settle a result count wherever they are.
module t;
  logic [99:0] a, b = '0, m;
  task show(input string set);
    $display("%s: == %b != %b ==? %b > %b | %b & %b ! %b", set,
             a == b, a != b, a ==? b, a > b, |a, &(~a), !a);
  endtask
  initial begin
    a = '0; a[3] = 1'bx; a[90] = 1'b1;
    show("low x, high 1");
    m = 1'bx ? a : b;
    $display("merged bits 90, 50, 3: %b%b%b", m[90], m[50], m[3]);
    a = '0; a[90] = 1'bx; a[3] = 1'b1;
    show("high x, low 1");
    a = '0; a[90] = 1'bx;
    show("high x");
    $display("~0 == '1: %b", (~b) == '1);
  end
endmodule
