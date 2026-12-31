// 81 soft constraints in one block: of the 80 on x the last one prevails, and the one of the lowest
// priority still holds because nothing contradicts it (18.5.13, 18.5.13.1).
module t;
  class C;
    rand int x, y;
    constraint c {
      soft y == 3;
      soft x == 1; soft x == 2; soft x == 3; soft x == 4; soft x == 5;
      soft x == 6; soft x == 7; soft x == 8; soft x == 9; soft x == 10;
      soft x == 11; soft x == 12; soft x == 13; soft x == 14; soft x == 15;
      soft x == 16; soft x == 17; soft x == 18; soft x == 19; soft x == 20;
      soft x == 21; soft x == 22; soft x == 23; soft x == 24; soft x == 25;
      soft x == 26; soft x == 27; soft x == 28; soft x == 29; soft x == 30;
      soft x == 31; soft x == 32; soft x == 33; soft x == 34; soft x == 35;
      soft x == 36; soft x == 37; soft x == 38; soft x == 39; soft x == 40;
      soft x == 41; soft x == 42; soft x == 43; soft x == 44; soft x == 45;
      soft x == 46; soft x == 47; soft x == 48; soft x == 49; soft x == 50;
      soft x == 51; soft x == 52; soft x == 53; soft x == 54; soft x == 55;
      soft x == 56; soft x == 57; soft x == 58; soft x == 59; soft x == 60;
      soft x == 61; soft x == 62; soft x == 63; soft x == 64; soft x == 65;
      soft x == 66; soft x == 67; soft x == 68; soft x == 69; soft x == 70;
      soft x == 71; soft x == 72; soft x == 73; soft x == 74; soft x == 75;
      soft x == 76; soft x == 77; soft x == 78; soft x == 79; soft x == 80;
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d x=%0d y=%0d", ret, c.x, c.y);
  end
endmodule
