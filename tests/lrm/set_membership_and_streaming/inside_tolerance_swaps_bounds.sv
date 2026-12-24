// 11.4.13: tolerance bounds that come out high to low are swapped, so the range is not empty.
module top;
  int a;
  logic [7:0] centre = 8'd2;
  logic [7:0] tolerance = 8'd5;
  logic [7:0] u;
  task unsigned_check(logic [7:0] v);
    u = v;
    $display("%0d unsigned bounds 253 and 7 %b", u, u inside {[centre +/- tolerance]});
  endtask
  initial begin
    for (a = -9; a <= -5; a++)
      $display("%0d negative value %b", a, a inside {[-7 +%- 25]});
    a = 6;
    $display("%0d negative tolerance %b", a, a inside {[10 +/- (-3)]});
    a = 7;
    $display("%0d negative tolerance %b", a, a inside {[10 +/- (-3)]});
    a = 13;
    $display("%0d negative tolerance %b", a, a inside {[10 +/- (-3)]});
    a = 14;
    $display("%0d negative tolerance %b", a, a inside {[10 +/- (-3)]});
    unsigned_check(6);
    unsigned_check(7);
    unsigned_check(253);
    unsigned_check(254);
  end
endmodule
