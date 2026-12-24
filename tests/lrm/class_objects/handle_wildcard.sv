// 11.4.6, 11.4.13: on handles, ==? and !=? are == and !=, and inside compares
// with ==. The handles are compared, not the objects, whose property is x.
class C;
  logic x;
endclass

module top;
  C p, same, other, none;
  initial begin
    p = new;
    same = p;
    other = new;
    $display("==? same %b, other %b, null %b", p ==? same, p ==? other, p ==? null);
    $display("!=? same %b, other %b, null %b", p !=? same, p !=? other, p !=? null);
    $display("inside, found %b, not found %b", p inside {null, same}, p inside {null, other});
    $display("null inside, found %b, not found %b", none inside {p, null}, none inside {p, other});
  end
endmodule
