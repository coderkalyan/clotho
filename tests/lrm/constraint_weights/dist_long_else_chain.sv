// A chain of 100 else if branches with a random condition can be solved, also if one branch has a
// dist. Its weights hold where that branch applies (18.5.3, 18.5.6, 18.3).
module t;
  class C;
    rand bit [6:0] k;
    rand bit [7:0] v;
    int want = -1;
    constraint limit { k < 100; }
    constraint choice { if (want >= 0) k == want; }
    constraint chain {
      if (k == 0) v == 100;
      else if (k == 1) v == 101;
      else if (k == 2) v == 102;
      else if (k == 3) v == 103;
      else if (k == 4) v == 104;
      else if (k == 5) v == 105;
      else if (k == 6) v == 106;
      else if (k == 7) v == 107;
      else if (k == 8) v == 108;
      else if (k == 9) v == 109;
      else if (k == 10) v == 110;
      else if (k == 11) v == 111;
      else if (k == 12) v == 112;
      else if (k == 13) v == 113;
      else if (k == 14) v == 114;
      else if (k == 15) v == 115;
      else if (k == 16) v == 116;
      else if (k == 17) v == 117;
      else if (k == 18) v == 118;
      else if (k == 19) v == 119;
      else if (k == 20) v == 120;
      else if (k == 21) v == 121;
      else if (k == 22) v == 122;
      else if (k == 23) v == 123;
      else if (k == 24) v == 124;
      else if (k == 25) v == 125;
      else if (k == 26) v == 126;
      else if (k == 27) v == 127;
      else if (k == 28) v == 128;
      else if (k == 29) v == 129;
      else if (k == 30) v == 130;
      else if (k == 31) v == 131;
      else if (k == 32) v == 132;
      else if (k == 33) v == 133;
      else if (k == 34) v == 134;
      else if (k == 35) v == 135;
      else if (k == 36) v == 136;
      else if (k == 37) v == 137;
      else if (k == 38) v == 138;
      else if (k == 39) v == 139;
      else if (k == 40) v == 140;
      else if (k == 41) v == 141;
      else if (k == 42) v == 142;
      else if (k == 43) v == 143;
      else if (k == 44) v == 144;
      else if (k == 45) v == 145;
      else if (k == 46) v == 146;
      else if (k == 47) v == 147;
      else if (k == 48) v == 148;
      else if (k == 49) v == 149;
      else if (k == 50) v == 150;
      else if (k == 51) v == 151;
      else if (k == 52) v == 152;
      else if (k == 53) v == 153;
      else if (k == 54) v == 154;
      else if (k == 55) v == 155;
      else if (k == 56) v == 156;
      else if (k == 57) v == 157;
      else if (k == 58) v == 158;
      else if (k == 59) v == 159;
      else if (k == 60) v dist {7 := 1, 9 := 3};
      else if (k == 61) v == 161;
      else if (k == 62) v == 162;
      else if (k == 63) v == 163;
      else if (k == 64) v == 164;
      else if (k == 65) v == 165;
      else if (k == 66) v == 166;
      else if (k == 67) v == 167;
      else if (k == 68) v == 168;
      else if (k == 69) v == 169;
      else if (k == 70) v == 170;
      else if (k == 71) v == 171;
      else if (k == 72) v == 172;
      else if (k == 73) v == 173;
      else if (k == 74) v == 174;
      else if (k == 75) v == 175;
      else if (k == 76) v == 176;
      else if (k == 77) v == 177;
      else if (k == 78) v == 178;
      else if (k == 79) v == 179;
      else if (k == 80) v == 180;
      else if (k == 81) v == 181;
      else if (k == 82) v == 182;
      else if (k == 83) v == 183;
      else if (k == 84) v == 184;
      else if (k == 85) v == 185;
      else if (k == 86) v == 186;
      else if (k == 87) v == 187;
      else if (k == 88) v == 188;
      else if (k == 89) v == 189;
      else if (k == 90) v == 190;
      else if (k == 91) v == 191;
      else if (k == 92) v == 192;
      else if (k == 93) v == 193;
      else if (k == 94) v == 194;
      else if (k == 95) v == 195;
      else if (k == 96) v == 196;
      else if (k == 97) v == 197;
      else if (k == 98) v == 198;
      else if (k == 99) v == 199;
    }
  endclass

  C c;
  int seven, nine;
  bit chain_ok, weights_ok;

  // By the Hoeffding bound a count of 400 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 65 && n < expected + 65;
  endfunction

  initial begin
    c = new;
    chain_ok = 1;
    repeat (200) begin
      if (c.randomize() != 1) chain_ok = 0;
      if (c.k == 60) begin
        if (c.v != 7 && c.v != 9) chain_ok = 0;
      end
      else if (c.v != 100 + c.k) chain_ok = 0;
    end
    if (chain_ok) $display("chain: ok");
    else $display("chain: wrong");

    c.want = 60;
    weights_ok = 1;
    repeat (400) begin
      if (c.randomize() != 1 || c.k != 60) weights_ok = 0;
      if (c.v == 7) seven++;
      if (c.v == 9) nine++;
    end
    if (!near(seven, 100) || !near(nine, 300) || seven + nine != 400) weights_ok = 0;
    if (weights_ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
