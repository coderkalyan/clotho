// 11.4.14.1, 13.5.3, 8.18: whether local members are accessible depends on where the stream is written, also for a default
// argument and the initializer of a property, which are evaluated elsewhere.
module top;
  typedef class Outer;
  class Inner;
    local byte s = 8'h11;
    class Reader;
      bit [7:0] copy = {>>{Outer::shared}};
    endclass
    static function bit [7:0] in_body();
      return {>>{Outer::shared}};
    endfunction
    static function bit [7:0] in_default(bit [7:0] v = {>>{Outer::shared}});
      return v;
    endfunction
    static function int count(int n = $countones(Outer::shared));
      return n;
    endfunction
    static function bit [7:0] in_array(bit [7:0] v = {>>{Outer::handles}});
      return v;
    endfunction
  endclass
  class Outer;
    static Outer shared;
    static Inner handles [1];
    Inner i = new;
  endclass
  Inner::Reader r;
  initial begin
    Outer::shared = new;
    Outer::handles[0] = Outer::shared.i;
    $display("%h", Inner::in_body());
    $display("%h", Inner::in_default());
    $display("%0d", Inner::count());
    $display("%h", Inner::in_array());
    r = new;
    $display("%h", r.copy);
  end
endmodule
